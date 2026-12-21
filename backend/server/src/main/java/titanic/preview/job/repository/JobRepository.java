package titanic.preview.job.repository;

import java.util.List;
import java.util.UUID;
import org.springframework.data.jpa.repository.JpaRepository;
import titanic.preview.job.entity.Job;

public interface JobRepository extends JpaRepository<Job, UUID> {

    List<Job> findByOrderId(UUID orderId);
}
